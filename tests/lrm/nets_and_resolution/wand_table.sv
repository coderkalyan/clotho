// 6.6.3, Table 6-3. Each line: the net type and one driver, then the net with the other
// driver at 0, 1, x, z.
module top;
  logic a, b;
  logic [1:0] r0, r1, rx, rz;
  wand w;
  triand t;
  assign w = a;
  assign w = b;
  assign t = a;
  assign t = b;
  task row(input logic p);
    a = p;
    b = 1'b0;
    #1 r0 = {w, t};
    b = 1'b1;
    #1 r1 = {w, t};
    b = 1'bx;
    #1 rx = {w, t};
    b = 1'bz;
    #1 rz = {w, t};
    $display("wand %b: %b %b %b %b", p, r0[1], r1[1], rx[1], rz[1]);
    $display("triand %b: %b %b %b %b", p, r0[0], r1[0], rx[0], rz[0]);
  endtask
  initial begin
    row(1'b0);
    row(1'b1);
    row(1'bx);
    row(1'bz);
  end
endmodule
