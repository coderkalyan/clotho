// A random index of a rand queue is limited to the elements it holds (7.10, 18.5.7.1,
// ruling).
module t;
  class C;
    rand bit [2:0] i;
    rand bit [3:0] q[$];
    constraint c { q[i] != 9; }
  endclass

  C c = new;
  bit [7:0] seen;
  int failed;

  initial begin
    c.q = '{0, 0, 0};
    repeat (400) begin
      if (!c.randomize() || c.q.size() != 3) failed++;
      else seen[c.i] = 1;
    end
    $display("failed %0d, i %8b", failed, seen);
  end
endmodule
