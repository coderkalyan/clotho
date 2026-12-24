// Two nettypes are different net types even with the same data type.
module top;
  typedef logic [3:0] nib_t;
  function automatic nib_t add_all(input nib_t driver[]);
    add_all = 4'd0;
    foreach (driver[i]) add_all += driver[i];
  endfunction
  nettype nib_t first_t with add_all;
  nettype nib_t second_t with add_all;

  first_t a;
  second_t b;
  alias a = b;
endmodule
