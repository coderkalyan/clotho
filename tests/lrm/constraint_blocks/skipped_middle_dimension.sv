// k is the third dimension (0 to 2), not the second (0 to 1).
module top;
  class C;
    rand bit [2:0] x;
    int a[2][2][3] = '{'{'{0, 0, 0}, '{1, 2, 3}}, '{'{0, 0, 0}, '{4, 5, 6}}};
    constraint c { foreach (a[i, , k]) x != a[i][1][k]; }
  endclass

  C c;
  bit [7:0] seen;
  int fails;

  initial begin
    c = new;
    repeat (400) begin
      if (c.randomize() != 1) fails++;
      seen[c.x] = 1;
    end
    $display("fails=%0d seen=%b", fails, seen);
  end
endmodule
