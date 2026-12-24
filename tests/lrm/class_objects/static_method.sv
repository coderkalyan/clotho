// 8.10: a static method is callable without an object and uses the static
// members of its class directly, and other members through a handle.
class Id;
  static int current = 0;
  int own = 5;
  static function int next_id();
    current = current + 1;
    return current;
  endfunction
  static function int skip_one();
    void'(next_id());
    return next_id();
  endfunction
  static function int own_of(Id h);
    return h.own;
  endfunction
  function int from_object();
    return next_id() + own;
  endfunction
endclass

module top;
  Id p;
  initial begin
    $display("no object %0d", Id::next_id());
    $display("static to static %0d", Id::skip_one());
    p = new;
    $display("through a handle %0d", p.next_id());
    $display("from an object method %0d", p.from_object());
    $display("handle argument %0d", Id::own_of(p));
  end
endmodule
