// 6.20.6: a const handle cannot itself be written.
module top;
  class C;
    int a;
  endclass
  initial begin
    const automatic C obj = new;
    obj = null;
  end
endmodule
