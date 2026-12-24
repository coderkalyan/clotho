// 6.6.3, Tables 6-3 and 6-4: three and four drivers of a wand and a wor. Each line: the first
// three drivers, then the wand and the wor; the fourth driver is z, and 0 in the last line.
module top;
  logic p, q, r, s;
  wand a;
  wor o;
  assign a = p;
  assign a = q;
  assign a = r;
  assign a = s;
  assign o = p;
  assign o = q;
  assign o = r;
  assign o = s;
  task show(input logic [2:0] v);
    {p, q, r} = v;
    #1 $display("%b: %b %b", v, a, o);
  endtask
  initial begin
    s = 1'bz;
    show(3'bzzz);
    show(3'bzz1);
    show(3'b001);
    show(3'b1z1);
    show(3'b01z);
    show(3'bx00);
    show(3'bx11);
    s = 1'b0;
    show(3'b11z);
  end
endmodule
