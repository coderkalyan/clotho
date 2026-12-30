// 10.4.2, 11.4.14: a nonblocking assignment to a whole array packs the stream now and writes every element later.
module top;
  logic [15:0] v = 16'h1234;
  logic [7:0] arr [2] = '{8'h00, 8'h00};
  initial begin
    arr <= #2 {<<8{v}};
    v = 16'h5678;
    #1 $display("before %h %h", arr[0], arr[1]);
    #2 $display("after %h %h", arr[0], arr[1]);
  end
endmodule
