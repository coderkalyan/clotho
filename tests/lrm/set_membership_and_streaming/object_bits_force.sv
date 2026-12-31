// Ruling on 10.6: a force or a procedural assign follows the properties of an object whose bits it takes.
module top;
  class C;
    byte a = 1;
  endclass
  C h = new;
  logic [7:0] z, w;
  initial begin
    force z = {>>{h}};
    assign w = byte'(h);
    #1 $display("%h %h", z, w);
    h.a = 5;
    #1 $display("%h %h", z, w);
    h = new;
    #1 $display("%h %h", z, w);
  end
endmodule
