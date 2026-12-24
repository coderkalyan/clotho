// 12.4: the first statement may be null; the else still belongs to that if.
module top;
  task check(logic a);
    $display("a=%b", a);
    if (a) ;
    else $display("else");
  endtask

  initial begin
    check(1);
    check(0);
  end
endmodule
