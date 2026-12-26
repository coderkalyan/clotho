// The solver compares as signed only if both operands are signed (18.3, 11.4.4).
module t;
  class P;
    rand bit signed [3:0] s;

    function void show(string name);
      bit seen[16];
      repeat (1000) if (this.randomize() == 1) seen[s + 8] = 1;
      $write("%s:", name);
      foreach (seen[i]) if (seen[i]) $write(" %0d", i - 8);
      $write("\n");
    endfunction
  endclass

  class BothSigned extends P;
    constraint c { s < 4'sd2; }
  endclass

  class Mixed extends P;
    constraint c { s < 4'd2; }
  endclass

  BothSigned b;
  Mixed m;

  initial begin
    b = new;
    m = new;
    b.show("signed");
    m.show("mixed");
  end
endmodule
