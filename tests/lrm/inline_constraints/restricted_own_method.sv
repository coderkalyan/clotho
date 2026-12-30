// In a method that randomizes its own object, a name that is not in the identifier list is
// looked up from the method and finds the property of the same object. It is still a random
// variable of the call (18.5.8, 18.7).
module t;
  class C;
    rand bit [15:0] x, y;

    function int one_listed();
      return randomize() with (y) { x == 300; y == 7; };
    endfunction

    function int none_listed();
      return randomize() with () { x == 400; y == 8; };
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.one_listed();
    $display("(y): %0d, %0d %0d", ret, c.x, c.y);
    ret = c.none_listed();
    $display("(): %0d, %0d %0d", ret, c.x, c.y);
  end
endmodule
