// An index outside an array of the caller is an evaluation error in the block. The element
// does not read as 0, and the call returns 0 and changes nothing (18.5.7.1, 18.5.12, 18.6.3,
// 18.7).
module t;
  class C;
    rand bit [15:0] x;

    function void post_randomize();
      $display("post");
    endfunction
  endclass

  C c;
  int list[3] = '{10, 20, 30};
  int ret;

  initial begin
    c = new;
    c.x = 5;
    for (int k = 3; k > 1; k--) begin
      ret = c.randomize() with { x == list[k]; };
      $display("list[%0d]: %0d, %0d", k, ret, c.x);
    end
  end
endmodule
