// Nonblocking updates that fall in one time step are performed in the order the
// statements were executed, also after an event control or a delay (4.6 b, 10.4.2).
interface bus;
  logic [7:0] d = 0, g = 0;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v, w;
  event e;

  initial begin
    v = b;
    w = a;
    v.d <= @(e) 8'h11;
    v.g <= #1 8'h11;
    #1;
    -> e;
    v.d <= 8'h22;
    v.g <= 8'h22;
    w.d <= 8'h33;
    #1;
    $display("after event %h %h", a.d, b.d);
    $display("after delay %h %h", a.g, b.g);
  end
endmodule
