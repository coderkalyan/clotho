// 11.5.1: as targets, the four indexed forms address the same bits as when
// read, most significant bit of the value first.
module t;
  logic [15:0] d;
  logic [0:15] u;
  int          i = 4;
  initial begin
    d = 16'h0000;
    d[i +: 4] = 4'b0111;
    $display("d+ %b", d);
    d = 16'h0000;
    d[i -: 4] = 4'b0111;
    $display("d- %b", d);
    u = 16'h0000;
    u[i +: 4] = 4'b0111;
    $display("u+ %b", u);
    u = 16'h0000;
    u[i -: 4] = 4'b0111;
    $display("u- %b", u);
  end
endmodule
