// A block that names an element which the object's array does not have is an evaluation
// error. The element is not created, does not read as 0, and nothing changes (18.4,
// 18.5.7.1, 18.5.12, 18.6.3, 18.7).
module t;
  class C;
    rand bit [15:0] data[];
    rand bit [15:0] x;

    function void post_randomize();
      $display("post");
    endfunction
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 5;
    ret = c.randomize() with { data[0] == 0; };
    $display("empty: %0d, size %0d, x %0d", ret, c.data.size(), c.x);
    c.data = '{7, 8};
    ret = c.randomize() with { data[2] == 0; };
    $display("two elements: %0d, size %0d: %0d %0d, x %0d", ret, c.data.size(), c.data[0],
             c.data[1], c.x);
  end
endmodule
