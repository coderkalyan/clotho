// An unpacked array of one int is not compatible with an int.
module top;
  typedef int anint [0:0];
  anint a;
  int i;
  initial begin
    i = a;
    $display("done");
  end
endmodule
