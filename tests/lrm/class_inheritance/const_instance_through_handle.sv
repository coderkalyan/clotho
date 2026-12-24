// 8.19: an instance constant cannot be assigned through a handle.
module t;
  class Base;
    const int id;
    function new(int n);
      id = n;
    endfunction
  endclass

  initial begin
    Base a;
    a = new(5);
    a.id = 70;
  end
endmodule
