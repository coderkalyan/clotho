// 12.5: the case expression is evaluated once and before the items, so an item
// expression that changes its variable does not change the value compared.
module top;
  int v = 1;

  function automatic int change();
    v = 2;
    return 0;
  endfunction

  initial begin
    case (v)
      change(): $display("zero");
      2:        $display("new value");
      1:        $display("old value");
    endcase
  end
endmodule
