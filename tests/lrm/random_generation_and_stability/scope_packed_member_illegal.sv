// 18.12, 6.24.3: a member of a packed structure is a part of one variable, not a variable.
module top;
  struct packed { bit [3:0] hi, lo; } p;
  int ok;
  initial begin
    ok = std::randomize(p.hi);
    $display("ok=%0d", ok);
  end
endmodule
