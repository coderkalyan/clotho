// The arguments of an object's randomize() are names of properties, not array elements.
module t;
  class C;
    rand bit [15:0] arr[2];
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize(arr[0]) with { arr[0] == 5; });
  end
endmodule
