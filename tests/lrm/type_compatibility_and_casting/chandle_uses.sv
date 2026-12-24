// A chandle can be a class property, a subroutine argument and a function result.
module top;
  class holder;
    chandle h;
  endclass
  function automatic chandle pass(chandle c);
    return c;
  endfunction
  function automatic bit is_null(chandle c);
    return c == null;
  endfunction
  holder o;
  chandle r;
  initial begin
    o = new;
    $display("property %b", is_null(o.h));
    r = pass(o.h);
    $display("result %b", is_null(r));
  end
endmodule
