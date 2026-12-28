/* 위험 판정 로직을 PC에서 확인하는 테스트. 보드가 없어도 실행된다.
 *   g++ -std=c++17 -Wall -Wextra tests/safety_logic_test.cpp -o safety_test && ./safety_test */
#include <cstdio>
#include "../firmware/anchor/safety_logic.h"

static int failed = 0;
static int checked = 0;

static void check(bool ok, const char *name)
{
  checked++;
  if (!ok) failed++;
  std::printf("%s %s\n", ok ? "[통과]" : "[실패]", name);
}

static TagState tagAt(double dist, int samples)
{
  TagState t = makeTagState(1);
  for (int i = 0; i < samples; i++) onDistance(t, dist);
  return t;
}

static void noRange(TagState &t, int times)
{
  for (int i = 0; i < times; i++) onNoRange(t);
}

int main()
{
  {
    TagState t = tagAt(10.0, 5);
    check(!t.inDanger, "멀리 있으면 안전하다");
    onDistance(t, 2.5);
    check(!t.inDanger, "한 번 튄 값으로는 울리지 않는다");
    check(onDistance(t, 2.5) == EVENT_DANGER_ENTER, "두 번 연속 가까우면 위험으로 바뀐다");
  }
  {
    TagState t = tagAt(3.0, 3);
    check(t.inDanger, "정확히 3.0m도 위험이다");
    for (int i = 0; i < 20; i++) onDistance(t, 3.1);
    check(t.inDanger, "3.0~3.2m 사이에서는 경고를 유지한다");
  }
  {
    TagState t = tagAt(2.0, 5);
    int samples = 0;
    while (t.inDanger && samples < 50) { onDistance(t, 5.0); samples++; }
    check(!t.inDanger, "충분히 멀어지면 해제된다");
    check(samples == 5, "해제는 중앙값이 바뀐 뒤 3번 연속 확인해야 한다");
  }
  {
    TagState t = tagAt(2.0, 5);
    noRange(t, 19);
    check(t.inDanger && !t.linkLost, "잠깐 끊긴 신호로는 상태가 바뀌지 않는다");
    check(onNoRange(t) == EVENT_LINK_LOST, "20번 끊기면 통신 이상으로 표시한다");
    noRange(t, 1000);
    check(t.inDanger && t.linkLost, "신호가 계속 끊겨도 경고를 끄지 않는다");
    onDistance(t, 2.0);
    check(t.inDanger && !t.linkLost, "신호가 돌아오면 통신 이상만 해제된다");
    for (int i = 0; i < 10; i++) onDistance(t, 5.0);
    check(!t.inDanger, "멀어진 거리를 확인하면 그때 해제된다");
  }
  {
    double d = -1.0;
    check(normalizeDistance(-0.2, &d) && d == 0.0, "바로 앞에서 나온 작은 음수는 0m로 본다");
    check(!normalizeDistance(-3.0, &d), "큰 음수는 버린다");
    check(!normalizeDistance(31.0, &d), "30m를 넘는 값은 버린다");
    TagState t = makeTagState(1);
    onDistance(t, 0.0);
    check(t.inDanger, "0m는 위험이다");
  }
  {
    TagState t = makeTagState(1);
    noRange(t, 9);
    check(t.pollSkip == 0, "9번까지는 계속 호출한다");
    check(onNoRange(t) == EVENT_SLOW_POLL && t.pollSkip == 4, "10번 응답이 없으면 5번에 1번만 호출한다");
    onDistance(t, 10.0);
    check(t.pollSkip == 0, "응답이 오면 바로 원래 속도로 돌아온다");
    TagState danger = tagAt(2.0, 5);
    noRange(danger, 100);
    check(danger.pollSkip == 0, "위험 상태인 태그는 느리게 호출하지 않는다");
  }

  std::printf("\n%d개 중 %d개 실패\n", checked, failed);
  return failed ? 1 : 0;
}
