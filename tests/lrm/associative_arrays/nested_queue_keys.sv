// 7.8.5, 7.9.2, 7.9.3: with queue indices of different sizes at both levels, exists() and
// delete() on an inner array touch that inner array only.
module top;
  typedef int q_t[$];
  int v[q_t][q_t];
  q_t a, b;
  initial begin
    a = {1};
    b = {2, 3};
    v[a][a] = 5;
    v[a][b] = 1;
    v[b][a] = 7;
    $display("exists %0d %0d %0d", v[a].exists(b), v[b].exists(a), v[b].exists(b));
    v[a].delete(b);
    $display("deleted exists %0d num %0d", v[a].exists(b), v[a].num());
    $display("others %0d %0d", v[a][a], v[b][a]);
  end
endmodule
