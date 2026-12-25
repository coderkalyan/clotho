// Descriptor 0 has no bit set, so it selects no file, and not the standard output
// either.
module descriptor_zero;
  initial begin
    $display("before");
    $fdisplay(0, "lost");
    $display("after");
  end
endmodule
