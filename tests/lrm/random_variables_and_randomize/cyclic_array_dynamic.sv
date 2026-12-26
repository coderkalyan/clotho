// The elements of a randc dynamic array are randc variables. The size is not
// constrained, so the array keeps the size it was given.
module t;
  class C;
    randc bit [9:0] d[];
    constraint each { foreach (d[i]) d[i] < 4; }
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
    c.d = new[3];
    repeat (50) begin
      for (int i = 0; i < 3; i++) seen[i] = '0;
      repeat (4) begin
        void'(c.randomize());
        for (int i = 0; i < 3; i++) seen[i][c.d[i]] = 1;
      end
      for (int i = 0; i < 3; i++)
        if (seen[i] != 4'b1111) ok = 0;
    end
    verdict("cycle of each element", ok);
  end
endmodule
