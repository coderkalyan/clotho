module top;
  int d [];
  function automatic void lengthen(ref int a [$]);
    a = {a, 4};
  endfunction
  initial begin
    lengthen(d);
  end
endmodule
