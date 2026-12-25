// A byte array is assigned like any other output variable, so a continuous assignment
// that reads an element sees the change.
module byte_array_triggers_event;
  byte b [0:1];
  byte second;

  assign second = b[1];

  initial begin
    #1 $swrite(b, "%0d", 56);
    #1 $display("second is %h", second);
  end
endmodule
