// 23.8.1: the whole compilation unit is searched before the parent module.
module child;
  initial #1 who();
endmodule

module top;
  child c();
  function void who();
    $display("parent");
  endfunction
endmodule

function void who();
  $display("unit");
endfunction
