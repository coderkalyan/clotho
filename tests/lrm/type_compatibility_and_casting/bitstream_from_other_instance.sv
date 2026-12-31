// 6.24.3: with a local member, only this can be cast; another instance cannot, even inside the class.
module top;
  class C;
    local int x = 7;
    function int raw(C other);
      return int'(other);
    endfunction
  endclass
  C a, b;
  initial begin
    a = new;
    b = new;
    $display("%0d", a.raw(b));
  end
endmodule
