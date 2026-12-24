// One change releases controls of different kinds: their updates keep statement order.
// Ruling on 4.6 b) and 10.4.2: a control on a select or an expression shares the moment of
// the signal's own controls. The text leaves this open.
module t;
  bit c = 0, k = 0;
  logic [7:0] v = 8'h00;
  int a1 = 0, a2 = 0, b1 = 0, b2 = 0, d1 = 0, d2 = 0;
  initial begin
    a1 <= @(posedge c) 1;
    a1 <= @(c) 2;
    a2 <= @(c) 1;
    a2 <= @(posedge c) 2;

    b1 <= @(v[0]) 1;
    b1 <= @(v) 2;
    b2 <= @(v) 1;
    b2 <= @(v[0]) 2;

    d1 <= @(c ^ k) 1;
    d1 <= @(c) 2;
    d2 <= @(c) 1;
    d2 <= @(c ^ k) 2;

    #1 c = 1;
    v[0] = 1'b1;
    #1 $display("edge, change %0d", a1);
    $display("change, edge %0d", a2);
    $display("select, signal %0d", b1);
    $display("signal, select %0d", b2);
    $display("expression, signal %0d", d1);
    $display("signal, expression %0d", d2);
  end
endmodule
