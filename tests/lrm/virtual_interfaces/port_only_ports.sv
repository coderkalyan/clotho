// 23.3.3.2, 25.9: an interface whose members are all ref ports, connected to variables of a
// package in one instance and of a module in another.
package pkg;
  int g = 3;
  int q[$];
endpackage

interface bus(ref int r, ref int q [$]);
endinterface

module top;
  int x = 7;
  int xq[$];
  bus i0(pkg::g, pkg::q);
  bus i1(x, xq);
  virtual bus v;

  initial begin
    for (int k = 0; k < 2; k++) begin
      if (k == 0) v = i0;
      else v = i1;
      fork
        begin
          @(v.r);
          $display("woke %0d", v.r);
        end
      join_none
      #1 v.r += 1;
      v.q.push_back(k);
      #1 $display("%0d %0d %0d", v.r, v.q.size(), v.q[0]);
    end
    $display("%0d %0d %0d %0d", pkg::g, x, pkg::q[0], xq[0]);
  end
endmodule
