// 18.14.1: each module instance has its own initialization RNG, and all of
// them start from the default seed. The only process of one instance is
// therefore seeded like the only process of another.
module leaf;
  bit [3:0][31:0] s;

  initial
    for (int i = 0; i < 4; i++) s[i] = $urandom;
endmodule

module top;
  leaf u1();
  leaf u2();

  initial begin
    #1;
    $display("instances agree: %b", u1.s == u2.s);
  end
endmodule
