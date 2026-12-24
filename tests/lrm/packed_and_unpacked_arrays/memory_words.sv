module top;
  logic [7:0] mema [0:255];
  logic [7:0] addr, data;
  initial begin
    mema[5] = 8'hA5;
    mema[3] = 8'd5;
    addr = 8'd5;
    data = mema[addr];
    $display("%h", data);
    $display("%h", mema[mema[3]]);
    $display("%h %h %h", mema[4], mema[6], mema[255]);
  end
endmodule
