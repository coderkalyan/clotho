// The b, o and h forms set the radix of arguments that have no format
// specification; an explicit specification wins over the form of the task.
module top;
  logic [7:0] v = 8'h2a;
  initial begin
    $display(v);
    $displayb(v);
    $displayo(v);
    $displayh(v);
    $write(v, "|");
    $writeb(v, "|");
    $writeo(v, "|");
    $writeh(v, "|");
    $display;
    $displayh("%0d", v);
    $displayb("%h", v);
  end
endmodule
