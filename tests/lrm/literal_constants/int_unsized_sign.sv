// 5.7.1, 11.3.3: an unsized decimal is signed without a base and with 'sd, and
// unsigned with 'd.
module t;
  int a;
  initial begin
    a = -12 / 3;
    $display("-12/3 %0d", a);
    a = -'sd12 / 3;
    $display("-'sd12/3 %0d", a);
    a = -4'sd12 / 3;
    $display("-4'sd12/3 %0d", a);
    $display("-12<0 %b", -12 < 0);
    $display("-'d12<0 %b", -'d12 < 0);
  end
endmodule
