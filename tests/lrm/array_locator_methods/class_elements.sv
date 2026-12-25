// For class handles the handle itself is returned, not a copy of the object (7.12.1).
class Box;
  int id;
  function new(int n);
    id = n;
  endfunction
endclass

module top;
  Box a[3];
  Box r[$];
  initial begin
    foreach (a[i]) a[i] = new(i + 1);
    r = a.find(x) with (x.id == 2);
    $display("size %0d same %0d", r.size(), r[0] == a[1]);
    r[0].id = 20;
    $display("id %0d", a[1].id);
  end
endmodule
