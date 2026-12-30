// A unique group in a block that is switched off is not considered (18.9).
module t;
  class C;
    rand bit a, b;
    constraint u { unique {a, b}; }

    function void show(string name);
      bit seen[4];
      bit failed = 0;
      repeat (200) begin
        if (this.randomize() != 1) failed = 1;
        seen[{a, b}] = 1;
      end
      $write("%s failed: %0d, ab:", name, failed);
      foreach (seen[i]) if (seen[i]) $write(" %02b", i[1:0]);
      $write("\n");
    endfunction
  endclass

  C c;

  initial begin
    c = new;
    c.show("on");
    c.u.constraint_mode(0);
    c.show("off");
    c.u.constraint_mode(1);
    c.show("on again");
  end
endmodule
