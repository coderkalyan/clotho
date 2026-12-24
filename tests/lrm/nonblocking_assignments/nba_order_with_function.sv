// 4.6 b), 13.4.4: assignments made in a function and by its caller are performed in
// one execution order.
module top;
  int a, b;

  function void seta(input int v);
    a <= v;
  endfunction

  function void setb(input int v);
    b <= v;
  endfunction

  initial begin
    a <= 1;
    seta(2);
    setb(1);
    b <= 2;
    #1;
    $display("function last a=%0d", a);
    $display("caller last b=%0d", b);
  end
endmodule
