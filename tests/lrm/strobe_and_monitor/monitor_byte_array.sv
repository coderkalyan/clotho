// An argument that is a whole unpacked array changes when one of its elements does.
module top;
  byte msg [0:2];

  initial begin
    $monitor("%s", msg);
    msg[0] = "c";
    msg[1] = "a";
    msg[2] = "t";
    #10 msg[0] = "b";
    #10 $finish;
  end
endmodule
