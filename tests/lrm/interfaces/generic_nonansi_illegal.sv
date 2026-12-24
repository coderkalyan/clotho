// 25.3.3: a generic interface port cannot be declared in the non-ANSI style.
interface bus;
  logic v;
endinterface

module m(p); interface p; endmodule module top; bus i(); m u(.p(i)); endmodule
