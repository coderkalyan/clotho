// File descriptor 32'h8000_0002 is STDERR and is already open. The .warns file
// requires the text to arrive there.
module fd_stderr;
  initial begin
    $display("before");
    $fdisplay(32'h8000_0002, "written to STDERR");
    $display("after");
  end
endmodule
