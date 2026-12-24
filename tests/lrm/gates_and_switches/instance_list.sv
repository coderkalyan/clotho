// 28.3: every instance in a list has the declared strength and delay; the names are optional.
module top;
  logic a = 1'b0;
  wire o1, o2, o3;
  buf (pull1, pull0) #4 g1 (o1, a), (o2, a), g3 (o3, a);
  initial begin
    #10 a = 1'b1;
    #3 $display("+3: %v %v %v", o1, o2, o3);
    #2 $display("+5: %v %v %v", o1, o2, o3);
  end
endmodule
