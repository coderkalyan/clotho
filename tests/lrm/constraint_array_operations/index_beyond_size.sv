// The size is chosen first and is not adjusted to a constant index (18.4, 18.5.7.1, ruling).
// When the call chooses size 1 or 2, d[2] is an evaluation error and the call returns 0.
module t;
  class C;
    rand bit [3:0] d[];
    constraint size { d.size() inside {[1:4]}; }
    constraint c { d[2] != 7; }
  endclass

  C c;
  bit fails, wrong;
  bit seen[8];

  initial begin
    c = new;
    repeat (100) begin
      if (c.randomize() != 1) fails = 1;
      else begin
        if (c.d.size() < 8) seen[c.d.size()] = 1;
        if (c.d.size() < 3) wrong = 1;
        else if (c.d[2] == 7) wrong = 1;
      end
    end
    $display("fails: %0d", fails);
    $display("wrong: %0d", wrong);
    $write("sizes of successful calls:");
    foreach (seen[k]) if (seen[k]) $write(" %0d", k);
    $write("\n");
  end
endmodule
