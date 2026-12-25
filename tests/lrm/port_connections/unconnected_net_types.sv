// 23.3.3.3, 6.6.5, 6.6.6: an unconnected input supplies z, which the port's own net
// type then resolves, so these ports do not read z.
module child(input tri0 a, input tri1 b, input supply0 c, input supply1 d);
endmodule

module top;
  child i(.a(), .b(), .c(), .d());

  initial begin
    #1 $display("tri0 %b", i.a);
    $display("tri1 %b", i.b);
    $display("supply0 %b", i.c);
    $display("supply1 %b", i.d);
  end
endmodule
