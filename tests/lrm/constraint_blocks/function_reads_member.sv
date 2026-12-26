// A function that reads a random member directly gets the value from before solving. Only an
// argument passes the new value, even if z is solved first for another call (18.5.11, ruling 4
// of completion-details).
module t;
  class C;
    rand bit [3:0] x, w, z;
    function bit [3:0] read_z();
      return z;
    endfunction
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c {
      z == 5;
      x == read_z();
      w == same(z);
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    repeat (2) begin
      ret = c.randomize();
      $display("returned %0d: x=%0d w=%0d z=%0d", ret, c.x, c.w, c.z);
    end
  end
endmodule
