// 6.6.1, Table 6-2: three and four drivers of a wire. Each line: the first three drivers; the
// fourth is z, and 0 in the last line.
// The lines with x beside 0 or 1 rest on a ruling: 28.12.3 b) read alone gives 0 and 1, but
// the table and 28.12.2 hold.
module top;
  logic p, q, r, s;
  wire w;
  assign w = p;
  assign w = q;
  assign w = r;
  assign w = s;
  task show(input logic [2:0] v);
    {p, q, r} = v;
    #1 $display("%b: %b", v, w);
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
