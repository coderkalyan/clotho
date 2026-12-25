module top;
  typedef int three_t [3:1];
  typedef int dynamic_t [];
  function automatic three_t make_fixed();
    three_t v;
    v = '{7, 8, 9};
    return v;
  endfunction
  function automatic dynamic_t make_dynamic();
    dynamic_t v;
    v = '{4, 5, 6};
    return v;
  endfunction
  initial begin
    $display("fixed: %0d %0d", make_fixed()[3], make_fixed()[1]);
    $display("dynamic: %0d %0d", make_dynamic()[0], make_dynamic()[2]);
    $finish;
  end
endmodule
