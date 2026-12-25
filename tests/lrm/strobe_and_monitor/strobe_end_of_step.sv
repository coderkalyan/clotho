// $strobe prints once, at the end of the time step of its call, with the values held then.
module top;
  int a;

  initial begin
    a = 1;
    $strobe("strobe a=%0d", a);
    $display("display a=%0d", a);
    a = 2;
    a <= 3;
    #10 a = 4;
    $display("next step a=%0d", a);
    #10 $finish;
  end
endmodule
