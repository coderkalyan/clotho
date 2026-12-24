// 28.8: tranif1 and rtranif1 conduct for control 1, tranif0 and rtranif0 for control 0.
module top;
  logic c;
  wire a, o1, o2, o3, o4;
  assign a = 1'b1;
  tranif1  t1 (a, o1, c);
  tranif0  t2 (a, o2, c);
  rtranif1 t3 (a, o3, c);
  rtranif0 t4 (a, o4, c);
  initial begin
    $display("c : tranif1 tranif0 rtranif1 rtranif0");
    c = 1'b0;
    #1 $display("0 : %v %v %v %v", o1, o2, o3, o4);
    c = 1'b1;
    #1 $display("1 : %v %v %v %v", o1, o2, o3, o4);
  end
endmodule
