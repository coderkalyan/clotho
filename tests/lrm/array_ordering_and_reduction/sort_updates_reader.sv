// 7.12.2, 10.3.2: sort() changes the elements, so a continuous assignment reading one updates.
module top;
  logic [7:0] a[3] = '{8'd30, 8'd20, 8'd10};
  wire [7:0] first;
  assign first = a[0];
  initial begin
    #1 $display("before %0d", first);
    a.sort();
    #1 $display("after %0d", first);
  end
endmodule
