// When the call chooses the size, the reduction covers the elements of the new size (18.5.7.2).
// Every allowed size has a solution, so the order of solving cannot make the call fail.
module t;
  class C;
    rand bit [1:0] d[];
    rand bit [1:0] q[$];
    constraint sizes { d.size() inside {[1:3]}; q.size() inside {[1:3]}; }
    constraint sums {
      d.sum() with (int'(item)) == 3;
      q.sum() with (int'(item)) == 3;
    }
  endclass

  C c;
  bit failed, wrong_d, wrong_q;
  bit seen_d[8], seen_q[8];
  int total;

  initial begin
    c = new;
    c.d = new[6];
    repeat (2000) begin
      if (c.randomize() != 1) failed = 1;
      total = 0;
      foreach (c.d[i]) total += c.d[i];
      if (total != 3) wrong_d = 1;
      total = 0;
      foreach (c.q[i]) total += c.q[i];
      if (total != 3) wrong_q = 1;
      if (c.d.size() < 8) seen_d[c.d.size()] = 1;
      if (c.q.size() < 8) seen_q[c.q.size()] = 1;
    end
    $display("failed: %0d", failed);
    $display("wrong dynamic array sum: %0d", wrong_d);
    $display("wrong queue sum: %0d", wrong_q);
    $write("dynamic array sizes:");
    foreach (seen_d[i]) if (seen_d[i]) $write(" %0d", i);
    $write("\nqueue sizes:");
    foreach (seen_q[i]) if (seen_q[i]) $write(" %0d", i);
    $write("\n");
  end
endmodule
