// A ref port is a variable of type logic when only a range or nothing is written,
// and later ports inherit ref. A write inside is seen outside at once.
module m(ref [5:0] x, y, ref z [3:0], w);
  task bump();
    x = x + 1;
    y = y + 2;
    z[2] = 1'b1;
    w = ~w;
  endtask
endmodule

module top;
  logic [5:0] vx, vy;
  logic vz [3:0];
  logic vw;
  m u(vx, vy, vz, vw);
  initial begin
    vx = 6'd1;
    vy = 6'd2;
    vz[3] = 1'b0;
    vz[2] = 1'b0;
    vz[1] = 1'b0;
    vz[0] = 1'b0;
    vw = 1'b0;
    u.bump();
    $display("%0d %0d %b%b%b%b %b", vx, vy, vz[3], vz[2], vz[1], vz[0], vw);
  end
endmodule
