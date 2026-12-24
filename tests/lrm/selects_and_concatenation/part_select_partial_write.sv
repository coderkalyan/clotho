// 11.5.1: a write partly out of range changes only the bits in range, each of
// which receives the bit of the value that belongs to its address.
module t;
  logic [7:0] d;
  logic [0:7] u;
  int         i;
  initial begin
    i = 6;
    d = 8'h00;
    d[i +: 4] = 4'b0110;
    $display("d above %b", d);
    u = 8'h00;
    u[i +: 4] = 4'b0110;
    $display("u above %b", u);
    i = -2;
    d = 8'h00;
    d[i +: 4] = 4'b1001;
    $display("d below %b", d);
    u = 8'h00;
    u[i +: 4] = 4'b1001;
    $display("u below %b", u);
  end
endmodule
