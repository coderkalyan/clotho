// A guard on a variable of the caller prevents an index outside an array of the caller
// (18.5.7.1, 18.5.12, 18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c;
  int list[3] = '{10, 20, 30};
  int ret;

  initial begin
    c = new;
    for (int k = 2; k < 4; k++) begin
      ret = c.randomize() with {
        k < 3 -> x == list[k];
        k >= 3 -> x == 99;
      };
      $display("k=%0d: %0d, %0d", k, ret, c.x);
    end
  end
endmodule
