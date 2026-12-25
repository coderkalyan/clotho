module top;
  int x;
  int y;
  function automatic void lengthen(ref int a [$]);
    a = {a, 4};
  endfunction
  initial begin
    lengthen({x, y});
  end
endmodule
