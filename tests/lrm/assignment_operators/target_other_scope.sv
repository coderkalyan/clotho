// A.8.5: the target can be named through a package or a hierarchical path.
package pkg;
  int n = 1;
endpackage
module child;
  int n = 5;
endmodule
module top;
  child c ();
  initial begin
    pkg::n += 4;
    c.n++;
    $display("pkg=%0d child=%0d", pkg::n, c.n);
  end
endmodule
