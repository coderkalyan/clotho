// A tolerance range in a block that is switched off restricts neither the value nor the
// center. In 2 bits the bounds wrap for centers 0 and 3, and are swapped (18.9, 11.4.13).
module t;
  class C;
    rand bit [1:0] x, a;
    constraint c { x inside {[a +/- 1]}; }

    function void show(string name);
      bit seen[4][4];
      bit failed = 0;
      repeat (500) begin
        if (this.randomize() != 1) failed = 1;
        seen[a][x] = 1;
      end
      $display("%s failed: %0d", name, failed);
      for (int i = 0; i < 4; i++) begin
        $write("%s a=%0d x:", name, i);
        for (int j = 0; j < 4; j++) if (seen[i][j]) $write(" %0d", j);
        $write("\n");
      end
    endfunction
  endclass

  C c;

  initial begin
    c = new;
    c.show("on");
    c.c.constraint_mode(0);
    c.show("off");
  end
endmodule
