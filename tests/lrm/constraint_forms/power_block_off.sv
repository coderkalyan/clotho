// A power in a block that is switched off excludes no operands, not even 0 to a negative
// power (18.9, Table 11-4).
module t;
  class C;
    rand bit signed [2:0] b, e, y;
    constraint operands { b inside {0, 1}; e inside {-1, 1}; }
    constraint p { y == b ** e; }

    function void show(string name);
      bit seen[2][2];
      bit failed = 0;
      repeat (300) begin
        if (this.randomize() != 1) failed = 1;
        seen[b][e == 1] = 1;
      end
      $write("%s failed: %0d, operands:", name, failed);
      foreach (seen[i, j]) if (seen[i][j]) $write(" %0d ** %0d", i, j == 1 ? 1 : -1);
      $write("\n");
    endfunction
  endclass

  C c;

  initial begin
    c = new;
    c.show("on");
    c.p.constraint_mode(0);
    c.show("off");
  end
endmodule
