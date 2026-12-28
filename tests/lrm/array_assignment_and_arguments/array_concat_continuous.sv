// 10.10, 10.3.2: a continuous assignment of an unpacked array concatenation follows each of its items.
module top;
  byte x = 8'h01;
  byte y = 8'h02;
  byte arr [2];
  assign arr = {y, x};
  initial begin
    #1 $display("start %h %h", arr[0], arr[1]);
    x = 8'h03;
    #1 $display("changed %h %h", arr[0], arr[1]);
  end
endmodule
