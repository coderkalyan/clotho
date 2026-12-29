// 11.4.14, 10.3.2: a continuous assignment drives a whole unpacked array or struct from a stream.
module top;
  logic [15:0] v = 16'h1234;
  logic [7:0] arr [2];
  struct {
    logic [3:0] a;
    logic [11:0] b;
  } s;
  assign arr = {<<8{v}};
  assign s = {>>{v}};
  initial begin
    #1 $display("array %h %h struct %h %h", arr[0], arr[1], s.a, s.b);
    v = 16'h5678;
    #1 $display("array %h %h struct %h %h", arr[0], arr[1], s.a, s.b);
  end
endmodule
