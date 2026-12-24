// A port identifier of a modport expression is visible through a handle that
// selects the modport, and means what that modport says.
interface bus;
  logic [7:0] r = 8'h00;
  modport low (output .P(r[3:0]));
  modport high (output .P(r[7:4]));
endinterface

module top;
  bus a();
  bus b();
  virtual bus.low l;
  virtual bus.high h;

  initial begin
    l = b;
    h = b;
    l.P = 1;
    $display("low %h %h", a.r, b.r);
    h.P = 2;
    $display("high %h %h", a.r, b.r);
  end
endmodule
