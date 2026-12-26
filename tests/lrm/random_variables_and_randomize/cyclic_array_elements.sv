// Each element of a randc array has its own cycle over its own permitted values.
module t;
  class C;
    randc bit [1:0] a[3];
    constraint each { foreach (a[i]) a[i] != i; }
  endclass

  C c;
  bit [3:0] seen[3];
  bit ok = 1;

  function void verdict(string what, bit good);
    if (good) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (50) begin
      for (int i = 0; i < 3; i++) seen[i] = '0;
      repeat (3) begin
        void'(c.randomize());
        for (int i = 0; i < 3; i++) seen[i][c.a[i]] = 1;
      end
      if (seen[0] != 4'b1110) ok = 0;
      if (seen[1] != 4'b1101) ok = 0;
      if (seen[2] != 4'b1011) ok = 0;
    end
    verdict("cycle of each element", ok);
  end
endmodule
