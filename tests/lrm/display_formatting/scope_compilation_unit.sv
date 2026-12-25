// Outside every design element %m starts with "$unit::", for a function and for
// a method of a class.
function automatic void fn();
  $display("function %m");
endfunction

class Item;
  function void who();
    $display("method %m");
  endfunction
endclass

module top;
  initial begin : caller
    Item i;
    fn();
    i = new;
    i.who();
  end
endmodule
