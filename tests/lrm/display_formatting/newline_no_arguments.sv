// $display ends its output with a newline and $write does not; without
// arguments $display prints only the newline and $write prints nothing.
module top;
  initial begin
    $write("a");
    $write("b");
    $display("c");
    $write;
    $write();
    $display("d");
    $display;
    $display();
    $display("e");
  end
endmodule
