// Every format letter may be written in uppercase; %x is the same as %h.
module top;
  logic [7:0] v = 8'h57;
  initial begin
    $display("%H %X %x", v, v, v);
    $display("%D %O %B", v, v, v);
    $display("%C %S %M", v, v);
  end
endmodule
