// 4.9.6, 7.2.1: a bit member of a net is a 4-state bit of that net. A gate drives it directly, so
// its z leaves the bit to the other driver. Only reading the member converts x to 0.
module top;
  logic d, en, j;
  wire struct packed {logic l; bit b;} s;
  bufif1 g1 (s.b, d, en);
  buf    g2 (s.b, j);
  task show;
    #1 $display("d=%b en=%b other=%b : net=%b member=%b", d, en, j, s, s.b);
  endtask
  initial begin
    d = 1'b0; en = 1'b0; j = 1'b1; show;
    d = 1'b0; en = 1'b1; j = 1'b1; show;
    d = 1'b1; en = 1'b1; j = 1'b1; show;
  end
endmodule
