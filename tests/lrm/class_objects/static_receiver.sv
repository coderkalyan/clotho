// 8.10: a static method called through a handle gets the arguments of the call
// and nothing for the handle, which may be null. If the handle comes from a
// function, that function is still called (11.3.5, 13.4.1).
class Pool;
  int id;
  static function void bump(ref int total, input int by);
    total = total + by;
  endfunction
  static task pause(int d);
    #d;
    $display("task: d %0d at %0d", d, $time);
  endtask
  static function void make(ref Pool h, input int id);
    h = new;
    h.id = id;
  endfunction
  static function int twice(int n);
    return 2 * n;
  endfunction
endclass

class User;
  Pool got;
  function void fill(Pool through);
    through.make(got, 6);
  endfunction
endclass

module top;
  Pool none, some;
  User u;
  int total = 10;
  int picks;
  int r;

  function automatic Pool pick();
    picks = picks + 1;
    return some;
  endfunction

  initial begin
    none.bump(total, 5);
    $display("ref int %0d", total);
    none.pause(3);
    u = new;
    u.fill(none);
    $display("ref handle, from a method %0d", u.got.id);
    some = new;
    r = pick().twice(4);
    $display("on a function result %0d, calls %0d", r, picks);
  end
endmodule
