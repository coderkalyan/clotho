// Two ports cannot have the same name, even with different expressions.
module m(.p(a), .p(b)); input a, b; endmodule
