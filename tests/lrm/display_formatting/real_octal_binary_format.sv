// %o and %b round a real to the nearest integer as %d does, ties away from zero, and do not
// print the bits of the real.
module top;
  initial begin
    $display("octal %0o %0o", 3.7, 2.5);
    $display("binary %0b %0b", 3.7, 2.5);
  end
endmodule
