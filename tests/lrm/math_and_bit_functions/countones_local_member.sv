module top;
  class item;
    int a = 1;
    local int b = 3;
  endclass
  item c;
  int n;
  initial begin
    c = new;
    n = $countones(c);
    $display("done");
  end
endmodule
