// 12.7.3, 23.7: a foreach-loop can iterate over an array that is a member of a
// structure.
module t;
  struct {
    int d[3];
    int q[$];
  } s;
  int sum;

  initial begin
    foreach (s.d[i]) s.d[i] = 10 * i;
    foreach (s.d[i]) s.q.push_back(s.d[i] + 1);
    foreach (s.q[i]) sum += s.q[i];
    $display("%0d %0d %0d %0d", s.d[0], s.d[1], s.d[2], sum);
  end
endmodule
